// 5.7.1, 10.3.2: a driver that is switched off with 'bz releases all 40 bits of
// the wire, also after it has driven a value.
module t;
  logic en1 = 0, en2 = 1;
  wire [39:0] bus;
  assign bus = en1 ? 40'h1 : 'bz;
  assign bus = en2 ? 40'hff_ffff_ffff : 'bz;
  initial begin
    #1 $display("driver 2 %h", bus);
    en2 = 0;
    #1 $display("none %h", bus);
    en1 = 1;
    #1 $display("driver 1 %h", bus);
  end
endmodule
