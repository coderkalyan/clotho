// 28.16.2, 28.16.2.2: only a third delay, after a rise and a fall delay, is a decay time;
// with one or two delays the charge is kept.
module top;
  logic en = 1;
  trireg #5 one;
  trireg #(4, 6) two;
  assign one = en ? 1'b1 : 1'bz;
  assign two = en ? 1'b1 : 1'bz;
  initial begin
    #100 en = 0;
    #1000 $display("one delay: %b", one);
    $display("two delays: %b", two);
    $finish;
  end
endmodule
