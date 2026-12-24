// 21.3.5: $fseek and $rewind cancel a pushed back character.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_ungetc_cancelled.txt", "w");
    $fwrite(fd, "abcd");
    $fclose(fd);
    fd = $fopen("file_input_ungetc_cancelled.txt", "r");
    code = $fgetc(fd);
    code = $ungetc("X", fd);
    code = $fseek(fd, 2, 0);
    code = $fgetc(fd); $display("after fseek %c", code);
    code = $ungetc("X", fd);
    code = $rewind(fd);
    code = $fgetc(fd); $display("after rewind %c", code);
    $fclose(fd);
  end
endmodule
