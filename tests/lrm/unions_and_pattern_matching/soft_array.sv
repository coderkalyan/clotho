module test;
  union soft { bit [7:0] a; bit [3:0] b; } [1:0] u;

  initial begin
    u = 16'habcd;
    $display("bits %0d", $bits(u));
    u[1].b = 4'h5;
    $display("whole %h", u);
  end
endmodule
