# Configuration mode

This mode is used to configure profiles. 

In this mode, controller is creating WIFI access point *("hxrct" without password by default)*, web and FTP servers.

*Profile 10 is reserved for **Configuration mode**. It is not necessary to upload **profile10.json**.* 


# Settings page

After connecting to AP, go to url http://192.168.4.1. The page is made for phones, and works in a browser on PC too.

- **Profiles** - list of profiles. Select a profile to change its mode and parameters, or to edit it as text. Changes are used when the profile is selected again.
- **Files** - upload, download, edit, rename or delete files. All files can be downloaded in one archive as a backup.
- **System** - error log, measured [frequency correction](mode_elrs.md#frequency-correction) of **ELRS** mode, free space, and settings of Configuration mode.

*Note: The phone may warn that this Wi-Fi network has no internet. Stay connected.*

*Note: Parameters of the profile that the page does not know, like **mapping**, are not changed when you save the form. Use **Edit as text** to change them.*

# Exploring filesystem using ftp

After connecting to AP, use ftp server **ftp:://192.168.4.1** to explore filesystem. Default credentials can be found below.

Directories are not supported.

# Changing AP Name, password etc.

It is possible to change **Configuration mode** default properties on the **System** page, or by uploading **profile10.json**.


**profile10.json** example:
```json
{
    "transmitter_mode" : "CONFIG",
    "ap_name" : "hxrct",
    "ap_password" : "",
    "ftp_user" : "anonymous",
    "ftp_password" : "anonymous"
}

```

As always, you can also upload whole filesystem with PlatformIO.
