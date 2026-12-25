// 21.3.5: a file open for update has one position: the byte after the last one
// read is the next to be written, and the reverse.
module top;
  integer fd, code;
  string s;
  initial begin
    fd = $fopen("file_input_update_position.txt", "w");
    $fwrite(fd, "abcdef");
    $fclose(fd);
    fd = $fopen("file_input_update_position.txt", "r+");
    code = $fgetc(fd);    $display("read %c", code);
    code = $fgetc(fd);    $display("read %c", code);
    $fwrite(fd, "X");
    code = $fgetc(fd);    $display("read %c", code);
    $fclose(fd);
    fd = $fopen("file_input_update_position.txt", "r");
    code = $fgets(s, fd); $display("file %s", s);
    $fclose(fd);
  end
endmodule
