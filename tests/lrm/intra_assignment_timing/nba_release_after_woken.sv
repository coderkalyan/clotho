// 4.5, 4.9.4, 9.4.5, 15.5.1: an update released by a nonblocking update enters the NBA
// region again, so the processes woken by the same edge run first, also after a #0.
interface bus;
  logic s = 0;
endinterface

module top;
  bus b ();
  virtual bus h = b;
  logic clk = 0;
  logic m [2] = '{0, 0};
  int i = 0;
  int q = 0;
  event e;

  always @(posedge clk) begin
    $display("variable: woken q=%0d e=%b", q, e.triggered);
    #0 $display("variable: after #0 q=%0d e=%b", q, e.triggered);
  end

  always @(posedge m[0]) begin
    $display("element: woken q=%0d", q);
    #0 $display("element: after #0 q=%0d", q);
  end

  always @(posedge b.s) begin
    $display("handle: woken q=%0d", q);
    #0 $display("handle: after #0 q=%0d", q);
  end

  initial begin
    q <= @(posedge clk) 1;
    ->> @(posedge clk) e;
    #1 clk <= 1;
    #1 $display("variable: next step q=%0d", q);
    q <= @(posedge m[0]) 2;
    #1 m[i] <= 1;
    #1 $display("element: next step q=%0d", q);
    q <= @(posedge b.s) 3;
    #1 h.s <= 1;
    #1 $display("handle: next step q=%0d", q);
  end
endmodule
