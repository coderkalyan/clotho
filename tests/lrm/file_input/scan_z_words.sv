// Table 21-7: %z reads s_vpi_vecval structures: aval then bval for each 32 bits
// (Figure 38-8), the structure holding the LSB first (21.2.1.1). The bytes of
// each word are equal, so the endianness of the machine does not matter.
// Low half:  aval 5a, bval 3c in each byte. High half: aval 41, bval 21.
module top;
  integer fd, code;
  logic [63:0] v;
  initial begin
    fd = $fopen("file_input_scan_z_words.txt", "wb");
    $fwrite(fd, "ZZZZ<<<<AAAA!!!!");
    $fclose(fd);
    fd = $fopen("file_input_scan_z_words.txt", "rb");
    code = $fscanf(fd, "%z", v);
    $display("%0d", code);
    $display("%b", v[63:32]);
    $display("%b", v[31:0]);
    $fclose(fd);
  end
endmodule
