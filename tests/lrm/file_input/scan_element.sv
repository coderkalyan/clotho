// 21.3.4.3: one element of a string array or of a queue as the destination; its
// neighbors keep their values.
module top;
  integer code;
  string names [0:2];
  int q [$];
  initial begin
    names = '{"-", "-", "-"};
    code = $sscanf("bob", "%s", names[1]);
    $display("string %0d %s %s %s", code, names[0], names[1], names[2]);
    q = '{1, 2, 3};
    code = $sscanf("7", "%d", q[1]);
    $display("queue %0d %0d %0d %0d", code, q[0], q[1], q[2]);
  end
endmodule
