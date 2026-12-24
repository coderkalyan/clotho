// A.6.7.1: a pattern on the left is a plain list of targets, with no replication.
module top;
  int v [2] = '{1, 2};
  int a;
  initial begin
    '{2{a}} = v;
    $display("%0d", a);
  end
endmodule
