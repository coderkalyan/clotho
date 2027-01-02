// 9.4.2, 9.4.3, 21.2, 25.9: event controls, wait statements, $monitor and $strobe on a ref
// port follow the variable connected to that instance, whether it is written by its name
// or through a handle.
interface bus(ref logic [1:0] p);
  int unused;
endinterface

module top;
  logic [1:0] a = 0, b = 0;
  bus i0(a);
  bus i1(b);
  virtual bus v0 = i0, v1 = i1;
  int pos[2], any[2], name[2];

  initial forever @(a) name[0]++;
  initial forever @(b) name[1]++;

  task automatic watch(virtual bus h, int k);
    fork
      forever @(posedge h.p[0]) pos[k]++;
      forever @(h.p) any[k]++;
      begin
        wait (h.p == 2'd3);
        $display("wait %0d at %0t", k, $time);
      end
    join_none
  endtask

  initial begin
    #1;
    watch(v0, 0);
    watch(v1, 1);
    // $strobe and $monitor are not ordered in one time step (4.4.2.9).
    #1 $strobe("strobe %0d %0d", v0.p, v1.p);
    a = 1;
    #1 $monitor("monitor %0t %0d %0d", $time, v0.p, v1.p);
    #1 v0.p = 2;
    #1 v1.p <= 3;
    #1 v0.p = 3;
    #1;
    foreach (pos[k]) $display("%0d pos %0d any %0d name %0d", k, pos[k], any[k], name[k]);
    $finish(0);
  end
endmodule
