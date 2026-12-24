// 28.3, 28.5, 6.7.1, 10.3: one delay specification holds for every item of the list after
// it and for every output of a gate.
module top;
  logic a = 0;
  wire g1, g2, o1, o2, c1, c2;
  wire #5 n1, n2;
  buf #5 b1(g1, a), b2(g2, a);
  buf #5 b3(o1, o2, a);
  assign n1 = a;
  assign n2 = a;
  assign #5 c1 = a, c2 = a;

  task show;
    $display("%0d gates=%b%b outputs=%b%b nets=%b%b assigns=%b%b", $time,
             g1, g2, o1, o2, n1, n2, c1, c2);
  endtask

  initial begin
    #100 a = 1;
    #4 show;
    #2 show;
    $finish;
  end
endmodule
