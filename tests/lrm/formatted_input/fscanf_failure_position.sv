// 21.3.4.3: when a number is left unfinished, only the offending character stays
// unread. The characters read before it are used up.
module fscanf_failure_position;
  int fd;
  real a;
  integer code, c;
  initial begin
    fd = $fopen("fscanf_failure_position.tmp", "w");
    $fwrite(fd, "1ex1e+ -x");
    $fclose(fd);
    fd = $fopen("fscanf_failure_position.tmp", "r");
    code = $fscanf(fd, "%f", a);
    c = $fgetc(fd);
    $display("exponent letter: %0d %0d", code, c);
    code = $fscanf(fd, "%f", a);
    c = $fgetc(fd);
    $display("exponent sign: %0d %0d", code, c);
    code = $fscanf(fd, "%f", a);
    c = $fgetc(fd);
    $display("sign: %0d %0d", code, c);
    $fclose(fd);
  end
endmodule
