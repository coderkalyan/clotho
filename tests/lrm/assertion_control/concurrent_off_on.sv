// 20.11: while Off (4), a concurrent assertion starts no attempts; On (3) resumes them.
module top;
  bit clk, v;
  int n;

  a1: assert property (@(posedge clk) v)
    $display("tick %0d: pass", n); else $display("tick %0d: fail", n);

  task tick(bit value);
    n++;
    v = value;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(1);
    $assertcontrol(4);
    tick(0);
    tick(1);
    $assertcontrol(3);
    tick(0);
  end
endmodule
