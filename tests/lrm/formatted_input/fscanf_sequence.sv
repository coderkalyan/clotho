// 21.3.4.3: $fscanf reads real numbers from a file, each call continuing where the
// last one stopped; a number may end at the end of the file, and the next call
// returns -1 and assigns nothing.
module fscanf_sequence;
  int fd;
  real a;
  integer code;
  initial begin
    fd = $fopen("fscanf_sequence.tmp", "w");
    $fwrite(fd, "1.5 -2.5e1\n\n3.25");
    $fclose(fd);
    fd = $fopen("fscanf_sequence.tmp", "r");
    code = $fscanf(fd, "%f", a);
    $display("%0d %f", code, a);
    code = $fscanf(fd, "%e", a);
    $display("%0d %f", code, a);
    code = $fscanf(fd, "%g", a);
    $display("%0d %f", code, a);
    code = $fscanf(fd, "%f", a);
    $display("%0d %f", code, a);
    $fclose(fd);
  end
endmodule
