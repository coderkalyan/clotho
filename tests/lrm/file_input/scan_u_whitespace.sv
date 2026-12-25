// Table 21-7: %u and %z read binary data, so a byte with the value of a white
// space character is data and is not skipped. The bytes of each word are equal,
// so the endianness of the machine does not matter.
module top;
  integer fd, code;
  logic [31:0] a, b;
  initial begin
    fd = $fopen("file_input_scan_u_whitespace.txt", "wb");
    $fwrite(fd, "    \n\n\n\n");
    $fwrite(fd, "    !!!!");  // aval 20, bval 21 in each byte
    $fclose(fd);
    fd = $fopen("file_input_scan_u_whitespace.txt", "rb");
    code = $fscanf(fd, "%u%u", a, b); $display("u %0d %h %h", code, a, b);
    code = $fseek(fd, 8, 0);
    code = $fscanf(fd, "%z", a);      $display("z %0d %b", code, a);
    $fclose(fd);
  end
endmodule
