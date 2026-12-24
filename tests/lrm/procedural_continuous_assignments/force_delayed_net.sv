// 10.6.2, 4.9.2, 28.16: by a ruling on 10.6.2 and 28.16, a net delay does not delay a force
// or a release, and later driver changes are delayed as usual. The force's source is
// followed at once too (38.34). A release gives the resolution of the drivers for every
// kind of net.
module top;
  logic [3:0] d = 4'd1;
  logic [3:0] s = 4'd9;
  logic one = 1'b1;
  logic zero = 1'b0;
  wire [3:0] #5 w;
  wand #5 wired_and;
  wire #5 gated;
  tri1 #5 pulled;

  assign w = d;
  assign wired_and = one;
  assign wired_and = zero;
  buf g (gated, one);

  initial begin
    #10 force w = s;
    #1 $display("forced: %0d", w);
    s = 4'd6;
    #1 $display("source changed: %0d", w);

    force wired_and = 1'b1;
    force gated = 1'b0;
    force pulled = 1'b0;
    #1 release wired_and;
    $display("wand with drivers 1 and 0 released: %b", wired_and);
    release gated;
    $display("net driven by a gate released: %b", gated);
    release pulled;
    $display("tri1 with no driver released: %b", pulled);

    release w;
    $display("released: %0d", w);
    d = 4'd2;
    #1 $display("driver changed 1 ago: %0d", w);
    #5 $display("driver changed 6 ago: %0d", w);
  end
endmodule
