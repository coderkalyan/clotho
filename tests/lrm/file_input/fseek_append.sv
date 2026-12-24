// 21.3.5: in a file opened for append, output goes to the end whatever $fseek
// did, and leaves the position at the end of the output.
module top;
  integer fd, code;
  string s;
  initial begin
    fd = $fopen("file_input_fseek_append.txt", "w");
    $fwrite(fd, "abc");
    $fclose(fd);
    fd = $fopen("file_input_fseek_append.txt", "a");
    code = $fseek(fd, 1, 0); $display("fseek %0d", code);
    $fwrite(fd, "XY");
    code = $ftell(fd);       $display("ftell %0d", code);
    $fclose(fd);
    fd = $fopen("file_input_fseek_append.txt", "r");
    code = $fgets(s, fd);    $display("file %s", s);
    $fclose(fd);
  end
endmodule
