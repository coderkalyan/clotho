// 7.10.1, 7.6: assigning a queue or a slice of one copies the elements; later
// changes to either side are not seen by the other.
module top;
  int q[$] = {1, 2, 3};
  int whole[$];
  int part[$];
  string sq[$] = {"one", "two"};
  string sp[$];

  initial begin
    whole = q;
    part = q[0:1];
    whole.push_back(4);
    whole[0] = 90;
    part[1] = 91;
    q[2] = 92;
    $display("q %0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    $display("whole %0d: %0d %0d %0d %0d", whole.size(), whole[0], whole[1], whole[2], whole[3]);
    $display("part %0d: %0d %0d", part.size(), part[0], part[1]);
    sp = sq;
    sp[0] = "changed";
    $display("strings %s %s, copy %s %s", sq[0], sq[1], sp[0], sp[1]);
    sq.delete();
    $display("strings %0d, copy %s %s", sq.size(), sp[0], sp[1]);
  end
endmodule
