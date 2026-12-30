// 11.4.14.2: re-ordering vectors wider than a machine word, 4-state and 2-state, of whole words or not.
module top;
  logic [99:0] v = 100'h123456789abcdef0123x56z78;
  logic [99:0] r;
  logic [100:0] odd, turned;
  bit [4095:0] big, back;
  bit [119:0] src;
  bit [59:0] x, y;
  int wrong;
  // 11.4.14.2: the number of bits of `back` that are not those of `big` in blocks of `s`, cut from
  // the right-most bit and placed in the reverse order.
  function automatic int misplaced(int s);
    misplaced = 0;
    for (int k = 0; k < 4096; k++) begin
      int blk = k / s;
      int size = 4096 - blk * s < s ? 4096 - blk * s : s;
      if (back[4096 - blk * s - size + k % s] !== big[k]) misplaced++;
    end
  endfunction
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
    r = {<<3{v}};
    $display("3 %h", r);
    r = {<<5{v}};
    $display("5 %h", r);
    r = {<<65{v}};
    $display("65 as cut: %b", r === {v[64:0], v[99:65]});
    // A short left-most block of 1, 2 and 1 bits among many narrow ones.
    odd = {v, 1'b1};
    turned = {<<2{odd}};
    $display("101 bits by 2: %h", turned);
    turned = {<<3{odd}};
    $display("101 bits by 3: %h", turned);
    turned = {<<4{odd}};
    $display("101 bits by 4: %h", turned);
    for (int i = 0; i < 128; i++) big[32 * i +: 32] = $urandom;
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
    back = {<<3{big}};
    $display("by 3, wrong bits: %0d", misplaced(3));
    back = {<<4{big}};
    $display("by 4, wrong bits: %0d", misplaced(4));
    back = {<<12{big}};
    $display("by 12, wrong bits: %0d", misplaced(12));
    back = {<<100{big}};
    $display("by 100, wrong bits: %0d", misplaced(100));
    // 11.4.14.3: unpacking reverses the blocks of the source.
    for (int i = 0; i < 4; i++) src[32 * i +: 32] = $urandom;
    {<<12{x, y}} = src;
    wrong = 0;
    for (int j = 0; j < 10; j++)
      if ({x, y}[12 * j +: 12] !== src[12 * (9 - j) +: 12]) wrong++;
    $display("unpack by 12, wrong blocks: %0d", wrong);
  end
endmodule
