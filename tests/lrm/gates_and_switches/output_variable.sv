// 10.3.2, 6.5: by ruling, a gate may drive a variable, although Syntax 28-1 and 4.9.6 speak only
// of nets. H becomes x, and a 2-state variable turns x and z into 0 (6.11.2).
module top;
  logic i, c;
  logic l, t;
  bit b;
  bit [3:0] v;
  buf    g1 (l, i);
  bufif1 g2 (t, i, c);
  bufif1 g3 (b, i, c);
  buf    g4 (v[2], i);
  task show;
    #1 $display("i=%b c=%b : buf=%b bufif1=%b bit=%b vector=%b", i, c, l, t, b, v);
  endtask
  initial begin
    i = 1'b1; c = 1'b1; show;
    i = 1'b1; c = 1'bx; show;
    i = 1'b1; c = 1'b0; show;
    i = 1'bx; c = 1'b1; show;
  end
endmodule
