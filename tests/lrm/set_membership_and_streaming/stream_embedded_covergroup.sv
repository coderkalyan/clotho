// 11.4.14.3, 19.4: the variable of an embedded covergroup is declared implicitly, so it is no
// part of the object's bits, in a stream, a cast, $bits or $countones.
module top;
  class Sampled;
    byte a = 5;
    covergroup cg;
      coverpoint a;
    endgroup
    function new();
      cg = new;
    endfunction
  endclass

  Sampled s = new;
  logic [7:0] x;

  initial begin
    x = {>>{s}};
    $display("%h %h %0d %0d", x, byte'(s), $bits(s), $countones(s));
    {>>{s}} = 8'h12;
    $display("%h %b", s.a, s.cg != null);
  end
endmodule
