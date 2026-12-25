// 21.3.4.1: $ungetc returns 0, the next $fgetc returns the character given to
// it, and the file itself is unchanged.
module top;
  integer fd, code;
  string s;
  initial begin
    fd = $fopen("file_input_ungetc_next.txt", "w");
    $fwrite(fd, "abc");
    $fclose(fd);
    fd = $fopen("file_input_ungetc_next.txt", "r");
    code = $fgetc(fd);       $display("read %c", code);
    code = $ungetc("X", fd); $display("ungetc %0d", code);
    code = $fgetc(fd);       $display("read %c", code);
    code = $fgetc(fd);       $display("read %c", code);
    $fclose(fd);
    fd = $fopen("file_input_ungetc_next.txt", "r");
    code = $fgets(s, fd);    $display("file %s", s);
    $fclose(fd);
  end
endmodule
