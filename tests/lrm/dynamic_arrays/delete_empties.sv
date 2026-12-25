// 7.5.3: delete() leaves no elements, so old values are not there after the next new[].
module test;
  int d[];
  initial begin
    d = new[2];
    d[0] = 5;
    d[1] = 6;
    d.delete();
    $display("%0d", d.size());
    d = new[2];
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
