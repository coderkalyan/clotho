// 21.3.4.3: %s reads into a variable of integral, unpacked array of byte or string
// data type, not into a real.
module scan_string_into_real;
  int fd;
  real a;
  integer code;
  initial begin
    fd = $fopen("scan_string_into_real.tmp", "w");
    $fwrite(fd, "12\n");
    $fclose(fd);
    fd = $fopen("scan_string_into_real.tmp", "r");
    code = $fscanf(fd, "%s", a);
    $fclose(fd);
  end
endmodule
