// 25.7.4, 23.3.3.5: one call of an extern forkjoin task runs the task once in
// every module that exports it to that interface instance, the elements of an
// instance array included. Each has the arguments and the interface of the call.
interface bus;
  int base, last;
  extern forkjoin task mark(input int v);
  modport target (input base, ref last, export mark);
endinterface

module memory (bus.target p);
  int runs = 0;
  int seen = 0;
  task p.mark(input int v);
    runs++;
    seen = p.base + v;
    p.last = v;
  endtask
endmodule

module top;
  bus x();
  bus y();
  memory x1(.p(x));
  memory y1(.p(y));
  memory ys [0:1] (.p(y));
  task report();
    $display("  x: last=%0d runs=%0d seen=%0d", x.last, x1.runs, x1.seen);
    $display("  y: last=%0d runs=%0d %0d %0d seen=%0d %0d %0d", y.last,
             y1.runs, ys[0].runs, ys[1].runs, y1.seen, ys[0].seen, ys[1].seen);
  endtask
  initial begin
    x.base = 100;
    y.base = 200;
    #1 y.mark(5);
    $display("called on y");
    report();
    x.mark(6);
    $display("called on x");
    report();
  end
endmodule
