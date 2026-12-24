// 10.4.2, 9.3.2, 25.9, 9.4.3: a forked process updates a whole queue by hierarchical
// instance name. That wakes a process waiting on the size through a handle to the
// instance, and none waiting through a handle to the other instance.
interface store_if;
  int q [$];
endinterface

module top;
  store_if s [2] ();
  virtual store_if v, w;

  int src4 [$];

  initial begin
    src4 = {11, 12, 13, 14};
    fork
      begin
        #1 s[1].q <= src4;
        #1 $display("other instance %0d", s[0].q.size());
      end
    join_none
  end

  initial begin
    v = s[1];
    wait (v.q.size() == 4);
    $display("write by name t=%0d %0d %0d", $time, v.q[0], v.q[3]);
  end

  initial begin
    w = s[0];
    wait (w.q.size() == 4);
    $display("other instance woken t=%0d", $time);
  end
endmodule
