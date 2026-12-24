// The two strengths may be given in either order, in a declaration or an assign, and each
// belongs to its own value. All eight driving strengths appear.
module top;
  logic a;
  wire (strong1, pull0) d1 = a;
  wire (supply0, weak1) d0 = a;
  wire s1, s0;
  assign (pull1, strong0) s1 = a;
  assign (weak0, supply1) s0 = a;

  task show;
    $display("declaration, strength1 first  %v", d1);
    $display("declaration, strength0 first  %v", d0);
    $display("assign, strength1 first       %v", s1);
    $display("assign, strength0 first       %v", s0);
  endtask

  initial begin
    a = 1'b1;
    #1 show;
    a = 1'b0;
    #1 show;
  end
endmodule
