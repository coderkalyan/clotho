// 23.3.3.2, 25.9: a ref port is the variable connected to it in that instance, and every
// read and write of it through a handle is one of that variable, including from the
// interface's own subroutines.
package pkg;
  logic [7:0] g = 8'h04;
endpackage

interface bus(ref logic [7:0] p);
  int calls = 0;
  task put(logic [7:0] x);
    calls++;
    p = x;
  endtask
  function logic [7:0] get();
    return p;
  endfunction
endinterface

module wrap(ref logic [7:0] x);
  bus u(x);
endmodule

module top;
  logic [7:0] a = 1, b = 2, c = 3;
  bus i0(a);
  bus i1(b);
  wrap w(c);
  bus i3(pkg::g);
  virtual bus v, h[4];

  function logic [7:0] actual(int k);
    case (k)
      0: return a;
      1: return b;
      2: return c;
      default: return pkg::g;
    endcase
  endfunction

  initial begin
    h = '{i0, i1, w.u, i3};
    foreach (h[k]) begin
      v = h[k];
      $display("%0d load %h %h", k, v.p, v.get());
      v.p = 8'h10 + k;
      $display(" blocking %h %h", actual(k), v.p);
      v.p += 8'h10;
      v.p[7] = 1;
      $display(" compound %h", actual(k));
      v.p <= 8'h30 + k;
      $display(" before nba %h", actual(k));
      #1 $display(" after nba %h %h", actual(k), v.p);
      v.p = #2 8'h40 + k;
      $display(" intra %h at %0t", actual(k), $time);
      v.p <= #2 8'h50 + k;
      #1 $display(" delayed %h", actual(k));
      #2 $display(" delayed %h", actual(k));
      v.put(8'h60 + k);
      $display(" task %h %h", actual(k), v.get());
    end
    a = 8'h70;
    c = 8'h72;
    $display("direct %h %h %h %h", h[0].p, h[1].p, h[2].p, h[3].p);
    $display("calls %0d %0d %0d %0d", i0.calls, i1.calls, w.u.calls, i3.calls);
    $display("vars %h %h %h %h", a, b, c, pkg::g);
  end
endmodule
