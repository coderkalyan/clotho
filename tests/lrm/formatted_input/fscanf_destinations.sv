// 21.3.4.3 with 6.12.1: $fscanf stores each result in the type of its variable: a
// real number rounded into an integer, an integer into a real, and a real number
// into a shortreal.
module fscanf_destinations;
  int fd;
  integer i;
  real a;
  shortreal s;
  integer code;
  initial begin
    fd = $fopen("fscanf_destinations.tmp", "w");
    $fwrite(fd, "2.5 12 1.25\n");
    $fclose(fd);
    fd = $fopen("fscanf_destinations.tmp", "r");
    code = $fscanf(fd, "%f %d %f", i, a, s);
    $display("%0d %0d %f %f", code, i, a, s);
    $fclose(fd);
  end
endmodule
