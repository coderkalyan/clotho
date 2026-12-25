// 21.3.4.3: an x or z bit in the format makes $sscanf and $fscanf return -1.
module top;
  integer fd, code, n;
  logic [15:0] fmt;
  initial begin
    fmt = "%d";
    fmt[1] = 1'bz;
    code = $sscanf("12", fmt, n); $display("sscanf %0d", code);
    fd = $fopen("file_input_scan_unknown_format.txt", "w");
    $fwrite(fd, "12");
    $fclose(fd);
    fd = $fopen("file_input_scan_unknown_format.txt", "r");
    code = $fscanf(fd, fmt, n);   $display("fscanf %0d", code);
    $fclose(fd);
  end
endmodule
