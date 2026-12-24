// 7.4.5: the size of a slice shall be constant; only its position can be variable.
module test;
  int d[];
  int f[2];
  int i;
  int j;
  initial begin
    d = new[5];
    i = 1;
    j = 2;
    f = d[i +: j];
    $display("%0d", d.size());
  end
endmodule
