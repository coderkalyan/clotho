// 21.3.7 with 21.3.8: reaching the end of the file is not an error to $ferror.
module top;
  integer fd, code, errno;
  string s;
  initial begin
    fd = $fopen("file_input_ferror_eof.txt", "w");
    $fwrite(fd, "a");
    $fclose(fd);
    fd = $fopen("file_input_ferror_eof.txt", "r");
    code = $fgetc(fd);
    code = $fgetc(fd);
    s = "old";
    errno = $ferror(fd, s);
    $display("%0d %0d [%s]", code, errno, s);
    $fclose(fd);
  end
endmodule
