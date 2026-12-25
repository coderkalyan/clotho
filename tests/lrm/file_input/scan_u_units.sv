// Table 21-7 with 21.2.1.1: the data for %u and %z come in units of 32 bits, so
// an 8-bit variable takes a whole unit: 4 bytes for %u, 8 for %z. The bytes of
// each word are equal, so the endianness of the machine does not matter.
module top;
  integer fd, code;
  logic [7:0] a, b;
  initial begin
    fd = $fopen("file_input_scan_u_units.txt", "wb");
    $fwrite(fd, "AAAABBBB");
    $fwrite(fd, "AAAA!!!!ZZZZ<<<<");
    $fclose(fd);
    fd = $fopen("file_input_scan_u_units.txt", "rb");
    code = $fscanf(fd, "%u%u", a, b); $display("u %0d %h %h", code, a, b);
    code = $fseek(fd, 8, 0);
    code = $fscanf(fd, "%z%z", a, b); $display("z %0d %b %b", code, a, b);
    $fclose(fd);
  end
endmodule
