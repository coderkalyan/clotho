// 11.4.1, 11.4.2, A.8.5: a concatenation is one target: a carry crosses it, and 1 is added once.
// Its operands can be part-selects and further concatenations.
module top;
  logic c;
  logic [7:0] a, w;
  logic [3:0] n, p, q, r;
  initial begin
    c = 0;
    a = 8'hfe;
    {c, a} += 1;
    $display("+= c=%b a=%h", c, a);
    {c, a}++;
    $display("++ c=%b a=%h", c, a);
    c = 1;
    a = 8'h01;
    {c, a}--;
    $display("-- c=%b a=%h", c, a);
    w = 8'h0f;
    n = 4'h0;
    {w[7:4], n} += 8'h11;
    $display("part-select w=%h n=%h", w, n);
    p = 4'h0;
    q = 4'hf;
    r = 4'hf;
    {p, {q, r}} += 1;
    $display("nested p=%h q=%h r=%h", p, q, r);
  end
endmodule
