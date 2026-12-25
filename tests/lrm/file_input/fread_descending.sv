// 21.3.4.4: loading starts at the lowest address of the memory and goes toward
// the highest, also when the range is declared descending.
module top;
  integer fd, code;
  logic [7:0] m [3:0];
  initial begin
    fd = $fopen("file_input_fread_descending.txt", "wb");
    $fwrite(fd, "ABCD");
    $fclose(fd);
    fd = $fopen("file_input_fread_descending.txt", "rb");
    code = $fread(m, fd);
    $display("%0d %c %c %c %c", code, m[0], m[1], m[2], m[3]);
    $fclose(fd);
  end
endmodule
