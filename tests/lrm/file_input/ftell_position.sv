// 21.3.5: $ftell returns the offset of the byte that is written or read next.
module top;
  integer fd, pos, code;
  string s;
  initial begin
    fd = $fopen("file_input_ftell_position.txt", "w");
    $fwrite(fd, "abc\ndef");
    pos = $ftell(fd); $display("after write %0d", pos);
    $fclose(fd);
    fd = $fopen("file_input_ftell_position.txt", "r");
    pos = $ftell(fd); $display("at start %0d", pos);
    code = $fgetc(fd);
    pos = $ftell(fd); $display("after fgetc %0d", pos);
    code = $fgets(s, fd);
    pos = $ftell(fd); $display("after fgets %0d", pos);
    $fclose(fd);
  end
endmodule
