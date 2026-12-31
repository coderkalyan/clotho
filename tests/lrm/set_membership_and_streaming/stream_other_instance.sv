// 11.4.14.1, 8.18: inside its class, a stream takes another instance with a local member, which a cast does not.
module top;
  class C;
    local byte a;
    function new(byte v);
      a = v;
    endfunction
    function byte get(C other);
      byte r;
      r = {>>{other}};
      return r;
    endfunction
  endclass
  C x, y;
  initial begin
    x = new(8'h01);
    y = new(8'h07);
    $display("%h", x.get(y));
  end
endmodule
