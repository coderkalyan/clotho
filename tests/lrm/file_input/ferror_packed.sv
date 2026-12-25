// 21.3.7: the description can go to a packed array of 640 bits, which is cleared
// when there was no error.
module top;
  integer fd, code, errno;
  logic [639:0] v;
  initial begin
    fd = $fopen("file_input_ferror_packed.txt", "w");
    $fwrite(fd, "abc");
    $fclose(fd);
    fd = $fopen("file_input_ferror_packed.txt", "r");
    v = 0;
    code = $fseek(fd, -1, 0);
    errno = $ferror(fd, v);
    $display("failed %0d %0d", errno != 0, v != 0);
    code = $fseek(fd, 1, 0);
    v = "old";
    errno = $ferror(fd, v);
    $display("succeeded %0d %0d", errno, v === 640'd0);
    $fclose(fd);
  end
endmodule
