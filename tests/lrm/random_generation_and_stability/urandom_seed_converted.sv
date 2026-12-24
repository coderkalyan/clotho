// 18.13.1: the seed may be any integral expression and is converted to the
// int of the prototype: high bits are cut off, x becomes 0.
module top;
  typedef bit [3:0][31:0] seq_t;
  seq_t narrow, wide, with_x;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    void'($urandom(3));
    narrow = draw();
    void'($urandom(64'h0000_0001_0000_0003));
    wide = draw();
    void'($urandom(4'b0x11));
    with_x = draw();
    $display("64-bit seed: %b", wide == narrow);
    $display("seed with x: %b", with_x == narrow);
  end
endmodule
