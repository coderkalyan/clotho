// 25.7.3: a task exported by one module is called by another through the
// interface. It runs in the exporting module and the caller waits for it.
interface bus;
  modport target (export store);
  modport initiator (import task store(input logic [7:0] v, input string tag, output int count));
endinterface

module memory (interface p);
  int stored = 0;
  logic [7:0] last;
  string last_tag;
  task p.store(input logic [7:0] v, input string tag, output int count);
    #4 last = v;
    last_tag = tag;
    stored = stored + 1;
    count = stored;
  endtask
endmodule

module cpu (interface p);
  int n;
  initial begin
    #1 p.store(8'h3c, "one", n);
    $display("count=%0d time=%0d", n, $time);
    p.store(8'h5a, "two", n);
    $display("count=%0d time=%0d", n, $time);
  end
endmodule

module top;
  bus b();
  memory m(.p(b.target));
  cpu c(.p(b.initiator));
  initial #20 $display("last=%h tag=%s", m.last, m.last_tag);
endmodule
