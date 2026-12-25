// 21.3.4 with Table 21-6: files opened with "w+" and "a+" are open for reading
// as well as writing.
module top;
  integer fd, code;
  string s;
  initial begin
    fd = $fopen("file_input_read_update_modes.txt", "w+");
    $fwrite(fd, "one");
    code = $rewind(fd);
    code = $fgets(s, fd); $display("w+ %0d %s", code, s);
    $fclose(fd);
    fd = $fopen("file_input_read_update_modes.txt", "a+");
    $fwrite(fd, "two");
    code = $rewind(fd);
    code = $fgets(s, fd); $display("a+ %0d %s", code, s);
    $fclose(fd);
  end
endmodule
