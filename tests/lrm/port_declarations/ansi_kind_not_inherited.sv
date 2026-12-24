// A port with a data type or a direction but no kind gets the default kind, not the
// kind of the port before it. Unwritten, a net is z, a tri1 net 1 and a variable x.
module m(output var logic a, [2:0] b,
         output wire c, integer d,
         output tri1 e, output f);
  initial begin
    #1;
    $display("range after var       %b", b);
    $display("integer after wire    %h", d);
    $display("direction after tri1  %b", f);
  end
endmodule

module top;
  m u();
endmodule
