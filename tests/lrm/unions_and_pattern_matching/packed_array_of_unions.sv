module test;
  union packed { bit [7:0] v; bit [1:0][3:0] n; } [2:0] p;

  initial begin
    p = 24'h123456;
    $display("bits %0d", $bits(p));
    $display("element %h nibble %h", p[2].v, p[1].n[1]);
    p[1].n[0] = 4'hf;
    $display("whole %h", p);
  end
endmodule
