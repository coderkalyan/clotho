// 21.3.5: after $ungetc, $ftell is one less, the offset of the byte read next.
// At the beginning of the file it stays 0.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_ftell_ungetc.txt", "w");
    $fwrite(fd, "abcd");
    $fclose(fd);
    fd = $fopen("file_input_ftell_ungetc.txt", "r");
    code = $fgetc(fd);
    code = $fgetc(fd);
    code = $fgetc(fd);
    code = $ungetc("X", fd);
    code = $ftell(fd); $display("inside %0d", code);
    code = $rewind(fd);
    code = $ungetc("X", fd);
    code = $ftell(fd); $display("beginning %0d", code);
    $fclose(fd);
  end
endmodule
