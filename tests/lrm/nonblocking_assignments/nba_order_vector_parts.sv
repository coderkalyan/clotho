// 4.6 b), 10.4.2, 9.4.5: writes to two parts of a vector stay on either side of a
// write to another variable executed between them.
module top;
  logic [7:0] v = 8'h00;
  logic b = 0;
  int i = 5;
  int p = 0, q = 0, r = 0;

  initial begin
    p <= @(posedge v[2]) 1;
    p <= @(posedge b) 2;
    q <= @(posedge b) 1;
    q <= @(posedge v[5]) 2;
    #1 v[2] <= 1;
    b <= 1;
    v[i] <= 1;
    #1 $display("part, variable, part %0d %0d", p, q);

    v = 8'h00;
    r <= @(posedge v[6]) 1;
    r <= @(posedge v[1]) 2;
    #1 v[6] <= 1;
    v[1] <= 1;
    #1 $display("high part, low part %0d", r);
  end
endmodule
