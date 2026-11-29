# DigiCam (the camera)

On the full Cardputer Zero (the Lite has no camera), the camera app is
**DigiCam**: the Cardputer as a silver point-and-shoot digital camera of the
2000s. It is installed from the **Apps** app, like the other apps, and brings
`rpicam-apps-lite` with it.

- **Photos** up to 8 megapixels, with scene modes (portrait, landscape, night,
  sports), white balance, exposure compensation, colour effects (Vivid,
  Neutral, Sepia, B&W, Retro), a fill flash, digital zoom, a self-timer that
  blinks the keyboard's lamp and the orange date stamp. Saved in
  `~/Pictures/DCIM/100DIGIC` as `IMG_0001.JPG` and on, with Exif.
- **Movies** with sound (Motion JPEG AVI, `MVI_0001.AVI`), which computers and
  phones play.
- **Playback**: browse, an index of nine, magnify, play movies, erase.
- **QR codes**: a Wi-Fi code joins the network (a phone's hotspot in one key
  press), a link opens on the monitor in Dock mode, a Syncthing ID is added to
  Sync, anything can be saved to `~/Notes/scans.txt`. Tether's "scan its QR
  code" opens this.

The keys, the settings and how it works are in its guide in the apps
repository:
[apps/camera/README.md](https://github.com/hartj77-blip/CardPuter-Apps.4ME-U/blob/main/apps/camera/README.md).
Press **H** in DigiCam for the quick guide card.

Up to Camera 1.1.2, the app handed the screen to M5Stack's
[CameraApp](https://github.com/CardputerZero/CameraApp) for photos. DigiCam
(Camera 2.0.0) is ZeroShell's own code and doesn't use it.

## Which way up

The Cardputer Zero's camera is mounted upside down. ZeroShell turns its camera
stream 180 degrees (`rpicam-vid --rotation 180`), so DigiCam, Mesh's QR codes and
any other app get the picture the right way up, and it sets
`ZEROOS_CAMERA_ROTATION=180` so an app that takes its own photos with
`rpicam-still` turns them the same way. ZeroOS 0.9.9 and older don't turn the
stream; DigiCam turns the picture itself there.

## If it says...

- **No camera found**: no sensor answered at boot. That is normal on the Lite.
  On the full model, check the camera's ribbon cable. Playback still works.
