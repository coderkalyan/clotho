interface class I;
endclass

class C implements I;
endclass

module top;
  C c;
  I i;
  initial begin
    c = new;
    i = c;
    $display("%0d", $bits(i));
  end
endmodule
