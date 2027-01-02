// 9.4.2, 9.4.3, 21.2, 25.9: event controls, wait statements, $monitor and $strobe on an
// inout port of an instance follow the net connected to that instance.
interface pad(inout wire p);
  int unused;
endinterface

module top;
  logic ra = 0, rb = 0;
  wire a = ra, b = rb;
  pad i0(a);
  pad i1(b);
  pad open();
  virtual pad v0 = i0, v1 = i1, vo = open;
  int pos[3], neg[3], any[3];

  task automatic watch(virtual pad h, int k);
    fork
      forever @(posedge h.p) pos[k]++;
      forever @(negedge h.p) neg[k]++;
      forever @(h.p) any[k]++;
      begin
        wait (h.p === 1'b1);
        $display("wait %0d at %0t", k, $time);
      end
    join_none
  endtask

  initial begin
    #1;
    watch(v0, 0);
    watch(v1, 1);
    watch(vo, 2);
    // $strobe and $monitor are not ordered in one time step (4.4.2.9).
    #1 $strobe("strobe %b %b %b", v0.p, v1.p, vo.p);
    ra = 1;
    #1 $monitor("monitor %0t %b %b %b", $time, v0.p, v1.p, vo.p);
    #1 ra = 0;
    #1 rb = 1;
    #1;
    foreach (pos[k]) $display("%0d pos %0d neg %0d any %0d", k, pos[k], neg[k], any[k]);
    $finish(0);
  end
endmodule
