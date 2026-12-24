// 11.4.1, 11.4.2, 7.4.5: the target is the selected bits, so a carry or borrow stops at their edge.
module top;
  logic [7:0] v;
  logic [3:0][7:0] p;
  logic [7:0] m[2];
  logic [127:0] w;
  initial begin
    v = 8'h1f;
    v[3:0] += 1;
    $display("low part v=%h", v);
    v = 8'h0f;
    v[7:4]--;
    $display("high part v=%h", v);
    v = 8'h01;
    v[0]++;
    $display("bit v=%h", v);
    p = 32'h0000ff00;
    p[1]++;
    $display("packed element p=%h", p);
    m = '{8'haa, 8'h0f};
    m[1][3:0] += 1;
    $display("part of element m=%h %h", m[0], m[1]);
    w = 0;
    w[67:60]--;
    $display("across bit 64 w=%h", w);
  end
endmodule
