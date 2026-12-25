// 10.4.2, 25.9, 9.4.3: only the elements of a dynamically sized array are barred as
// targets; a whole queue, dynamic array or associative array is a legal one. Its
// update wakes a process waiting on the size, whether the write reaches the interface
// by a handle or from its own function, and the wait by instance name or by a handle.
interface store_if;
  int q [$];
  int d [];
  int aa [int];
  int three [$] = {7, 8, 9};

  function void set();
    q <= three;
  endfunction
endinterface

module top;
  store_if s [2] ();
  virtual store_if v;
  virtual store_if va [2];

  int src_q [$];
  int src_d [];
  int src_aa [int];
  int handle_time = -1;

  initial begin
    v = s[1];
    va[0] = s[0];
    va[1] = s[1];
    src_q = {1, 2};
    src_d = '{3, 4, 5};
    src_aa[7] = 6;

    fork
      begin
        #1 v.q <= src_q;
        $display("queue before size=%0d", s[1].q.size());
        #1 va[1].d <= src_d;
        $display("dynamic before size=%0d", s[1].d.size());
        #1 v.aa <= src_aa;
        $display("associative before size=%0d", s[1].aa.num());
        #1 v.set();
        #1;
        $display("queue, wait by handle t=%0d", handle_time);
        $display("other instance %0d %0d %0d", s[0].q.size(), s[0].d.size(), s[0].aa.num());
      end
      begin
        wait (s[1].q.size() == 2);
        $display("queue, wait by name t=%0d %0d %0d", $time, s[1].q[0], s[1].q[1]);
      end
      begin
        wait (v.q.size() == 2);
        handle_time = $time;
      end
      begin
        wait (va[1].d.size() == 3);
        $display("dynamic t=%0d %0d %0d %0d", $time, va[1].d[0], va[1].d[1], va[1].d[2]);
      end
      begin
        wait (s[1].aa.num() == 1);
        $display("associative t=%0d %0d", $time, s[1].aa[7]);
      end
      begin
        wait (s[1].q.size() == 3);
        $display("function t=%0d %0d %0d %0d", $time, s[1].q[0], s[1].q[1], s[1].q[2]);
      end
    join_none
  end
endmodule
