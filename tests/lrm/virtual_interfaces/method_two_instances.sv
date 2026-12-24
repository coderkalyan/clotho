// Concurrent calls of an interface task in two instances: each has its own
// arguments, and its sibling calls and nonblocking updates stay in its instance.
interface bus;
  logic [7:0] d = 0;
  logic [7:0] seen = 0;

  function void poke(input logic [7:0] n);
    d = n;
  endfunction

  task automatic seq(input logic [7:0] x);
    poke(x);
    #1 d <= d + 1;
    seen = d;
    #1 poke(d + x);
  endtask
endinterface

module top;
  bus a();
  bus b();
  virtual bus v, w;

  initial begin
    v = a;
    w = b;
    fork
      v.seq(8'h10);
      w.seq(8'h20);
    join
    $display("seen %h %h", a.seen, b.seen);
    $display("d %h %h", a.d, b.d);
  end
endmodule
