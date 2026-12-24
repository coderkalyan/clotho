// 7.10.1, Table 7-1: a nonexistent chandle or event element reads as null.
module top;
  chandle hq[$];
  event vq[$];
  event ev, got;

  initial begin
    hq.push_back(null);
    vq.push_back(ev);
    got = vq[3];
    $display("chandle is null %0d", hq[3] == null);
    $display("event is null %0d", got == null);
    $display("sizes %0d %0d", hq.size(), vq.size());
  end
endmodule
