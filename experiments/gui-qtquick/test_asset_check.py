import io
import unittest

from PIL import Image

from asset_check import audit


def make_png(mode, draw):
    image = Image.new(mode, (128, 128))
    draw(image)
    buffer = io.BytesIO()
    image.save(buffer, format="PNG")
    buffer.seek(0)
    buffer.name = "synthetic.png"
    return buffer


class AssetCheckTests(unittest.TestCase):
    def test_all_clear_edges(self):
        def draw(image):
            for y in range(image.height):
                for x in range(image.width):
                    corner = ((x < 24 or x >= image.width - 24)
                              and (y < 24 or y >= image.height - 24))
                    if corner or x == 0 or y == 0 or x == image.width - 1 or y == image.height - 1:
                        image.putpixel((x, y), (0, 0, 0, 0))
                    else:
                        image.putpixel((x, y), (10, 20, 30, 255))

        result = audit(make_png("RGBA", draw), "character", (4, 4))
        self.assertTrue(result["alpha_present"])
        self.assertEqual(result["top_edge_transparent_fraction"], 1.0)
        self.assertEqual(result["bottom_edge_transparent_fraction"], 1.0)
        self.assertEqual(result["left_edge_transparent_fraction"], 1.0)
        self.assertEqual(result["right_edge_transparent_fraction"], 1.0)
        self.assertIsNone(result["alpha_warning"])

    def test_transparent_corners_opaque_middle_edge_warns(self):
        def draw(image):
            for y in range(image.height):
                for x in range(image.width):
                    transparent = ((x < 24 or x >= image.width - 24)
                                   and (y < 24 or y >= image.height - 24))
                    image.putpixel((x, y), (0, 0, 0, 0) if transparent else (10, 20, 30, 255))

        result = audit(make_png("RGBA", draw), "character", (4, 4))
        self.assertTrue(result["alpha_present"])
        self.assertLess(result["top_edge_transparent_fraction"], 0.5)
        self.assertIsNotNone(result["alpha_warning"])
        self.assertIn("edge", result["alpha_warning"])

    def test_no_alpha_channel(self):
        def draw(image):
            for y in range(image.height):
                for x in range(image.width):
                    image.putpixel((x, y), (10, 20, 30))

        result = audit(make_png("RGB", draw), "character", (4, 4))
        self.assertFalse(result["alpha_present"])
        self.assertEqual(result["alpha_warning"], "Image has no alpha channel")


if __name__ == "__main__":
    unittest.main()
