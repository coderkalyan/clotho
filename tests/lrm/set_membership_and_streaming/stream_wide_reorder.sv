// 11.4.14.2: re-ordering vectors wider than a machine word, 4-state and 2-state, of whole words or not.
module top;
  logic [99:0] v = 100'h123456789abcdef0123x56z78;
  logic [99:0] r;
  bit [4095:0] big, back;
  int wrong;
  initial begin
    r = {<<1{v}};
    $display("1 %h", r);
    r = {<<4{v}};
    $display("4 %h", r);
    r = {<<8{v}};
    $display("8 %h", r);
    r = {<<12{v}};
    $display("12 %h", r);
    r = {<<64{v}};
    $display("64 %h", r);
    for (int i = 0; i < 4096; i++) big[i] = (i % 7 == 1);
    back = {<<1{big}};
    wrong = 0;
    for (int i = 0; i < 4096; i++)
      if (back[i] !== big[4095 - i]) wrong++;
    $display("2-state 4096 bits by 1, wrong bits: %0d", wrong);
    back = {<<8{big}};
    wrong = 0;
    for (int i = 0; i < 4096; i++)
      if (back[i] !== big[8 * (511 - i / 8) + i % 8]) wrong++;
    $display("2-state 4096 bits by 8, wrong bits: %0d", wrong);
  end
endmodule
