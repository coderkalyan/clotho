// Table 21-7: %u and %z read words in the native endian format. The bytes are
// written one by one, so the result is that of a little endian machine, such as
// x86-64; a big endian one gives another.
module top;
  integer fd, code;
  logic [31:0] v;
  initial begin
    fd = $fopen("file_input_scan_native_endian.txt", "wb");
    $fwrite(fd, "%c%c%c%c", 8'h9a, 8'h78, 8'h60, 8'h5f);
    $fwrite(fd, "%c%c%c%c", 8'h9a, 8'h78, 8'h60, 8'h5f);
    $fwrite(fd, "%c%c%c%c", 8'h00, 8'h00, 8'h0f, 8'h0f);
    $fclose(fd);
    fd = $fopen("file_input_scan_native_endian.txt", "rb");
    code = $fscanf(fd, "%u", v); $display("u %0d %h", code, v);
    code = $fseek(fd, 4, 0);
    code = $fscanf(fd, "%z", v); $display("z %0d %h", code, v);
    $fclose(fd);
  end
endmodule
