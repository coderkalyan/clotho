// 21.3.7: $ferror reports on the most recent operation: an error, then, after an
// operation that succeeds, zero and a cleared string.
module top;
  integer fd, code, errno;
  string s;
  initial begin
    fd = $fopen("file_input_ferror_recent.txt", "w");
    $fwrite(fd, "abc");
    $fclose(fd);
    fd = $fopen("file_input_ferror_recent.txt", "r");
    code = $fseek(fd, -1, 0);
    errno = $ferror(fd, s);
    $display("failed %0d %0d", errno != 0, s.len() > 0);
    code = $fseek(fd, 1, 0);
    s = "old";
    errno = $ferror(fd, s);
    $display("succeeded %0d [%s]", errno, s);
    $fclose(fd);
  end
endmodule
