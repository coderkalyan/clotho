// 21.3.4.2: the most significant partial byte of a 20-bit variable does not
// count towards its size, so two characters fill it.
module top;
  integer fd, code;
  logic [19:0] v;
  initial begin
    fd = $fopen("file_input_fgets_partial_byte.txt", "w");
    $fwrite(fd, "abcd");
    $fclose(fd);
    fd = $fopen("file_input_fgets_partial_byte.txt", "r");
    code = $fgets(v, fd); $display("%0d %s", code, v[15:0]);
    code = $fgetc(fd);    $display("next %c", code);
    $fclose(fd);
  end
endmodule
