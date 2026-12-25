// 21.3.7 with 21.3.1: after $fopen failed and returned 0, $ferror gives a nonzero
// code and a description.
module top;
  integer fd, errno;
  string s;
  initial begin
    fd = $fopen("file_input_ferror_open_missing.txt", "r");
    $display("fd %0d", fd);
    errno = $ferror(fd, s);
    $display("%0d %0d", errno != 0, s.len() > 0);
  end
endmodule
