// Table 21-7: %u transfers as many bytes as fill the variable. The word holding
// the LSB comes first (21.2.1.1). The bytes of each word are equal, so the
// result does not depend on the endianness of the machine.
module top;
  integer fd, code;
  logic [63:0] v;
  logic [31:0] w;
  initial begin
    fd = $fopen("file_input_scan_u_words.txt", "wb");
    $fwrite(fd, "BBBBAAAACCCC");
    $fclose(fd);
    fd = $fopen("file_input_scan_u_words.txt", "rb");
    code = $fscanf(fd, "%u%u", v, w);
    $display("%0d %h %h", code, v, w);
    $fclose(fd);
  end
endmodule
