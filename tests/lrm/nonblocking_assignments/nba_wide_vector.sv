// 10.4.1, 10.4.2, 11.5.1, 4.6 b): on a very wide vector a blocking write shows at
// once and a nonblocking one does not; partial updates keep their place, order,
// neighbours and x and z bits, may span several machine words, and are clipped at
// both ends. The 2-state vector repeats the two cases that place bits by word.
module top;
  logic [8191:0] w;
  bit [8191:0] t;
  int i, j, k, m, n, p, b;

  initial begin
    w = '0;
    t = '0;
    i = 5000;
    j = 8000;
    k = 8188;
    m = 100;
    n = 700;
    p = 1020;
    b = -4;
    w[i] <= 1'b1;
    w[i - 1] = 1'b1;
    $display("before the update %b", w[5001:4998]);
    w[j +: 8] <= 8'ha5;
    w[k +: 8] <= 8'hff;
    w[m +: 8] <= 8'hff;
    w[m +: 4] <= 4'h0;
    w[n +: 16] <= 16'hxz01;
    w[p +: 72] <= 72'h123456789abcdef012;
    w[b +: 8] <= 8'h9f;
    t[p +: 72] <= 72'h123456789abcdef012;
    t[b +: 8] <= 8'h9f;
    i = 40;
    j = 48;
    k = 16;
    m = 8;
    n = 24;
    p = 56;
    b = 4;
    #1;
    $display("bit and blocking neighbour %b", w[5001:4998]);
    $display("part %h", w[8007:8000]);
    $display("off the top %h", w[8191:8184]);
    $display("overlapping %h", w[107:100]);
    $display("x and z %h", w[715:700]);
    $display("across words %h", w[1091:1020]);
    $display("below bit 0 %h", w[3:0]);
    $display("later indices %h", w[63:4]);
    $display("ones %0d", $countones(w));
    $display("2-state across words %h", t[1091:1020]);
    $display("2-state below bit 0 %h", t[3:0]);
    $display("2-state ones %0d", $countones(t));
  end
endmodule
