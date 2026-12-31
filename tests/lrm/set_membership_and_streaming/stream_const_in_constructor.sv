// Ruling on 11.4.14.3 and 8.19: `id` has its value from its declaration, so the constructor cannot unpack into it.
module top;
  class C;
    const byte id = 7;
    byte a;
    function new(shortint v);
      a = 0;
      {>>{this}} = v;
    endfunction
  endclass
  C c;
  initial c = new(16'hAABB);
endmodule
