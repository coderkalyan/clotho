// 28.16 with 9.4.1. Ruling, 9.4.1 speaks only of procedural delays: for gates and nets too,
// an x delay is zero and a negative one is a huge unsigned time. Each delay is converted
// before the smallest is taken.
module top;
  logic a = 0, b = 0;
  wire gmin;
  wire gneg;
  wire #(-1, 5) nneg;
  bufif1 #(4'bxxxx, 6, 9) g3(gmin, b, 1'b1);
  buf #(-1, 5) g4(gneg, a);
  assign nneg = a;
  initial begin
    #100 a = 1;
    b = 1'bx;
    #1 $display("x in the minimum: %b", gmin);
    #1000 $display("negative gate rise: %b", gneg);
    $display("negative net rise: %b", nneg);
    a = 1'bx;         // the lesser of the huge time and 5
    #4 $display("negative in the minimum, before: gate=%b net=%b", gneg, nneg);
    #2 $display("negative in the minimum, after: gate=%b net=%b", gneg, nneg);
    $finish;
  end
endmodule
