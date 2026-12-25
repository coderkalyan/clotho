// 5.9: a string literal is left-justified in an unpacked array of bytes, from the
// left bound. Elements after a shorter string become zero; a longer one loses its
// last characters. \0 is a character like any other.
module t;
  typedef struct {
    byte b [0:4];
  } rec_t;

  byte up [0:4] = "abc";
  byte down [4:0] = "ab";
  byte cut [0:2] = "hello";
  byte nul [0:3] = "a\0bc";
  bit [7:0] vec [0:1] = "AB";
  byte again [0:4] = "vwxyz";
  rec_t r;

  function automatic void show(byte a [0:4]);
    $display("argument %h %h %h %h %h", a[0], a[1], a[2], a[3], a[4]);
  endfunction

  initial begin
    $display("shorter %h %h %h %h %h", up[0], up[1], up[2], up[3], up[4]);
    $display("descending %h %h %h %h %h",
             down[4], down[3], down[2], down[1], down[0]);
    $display("longer %h %h %h", cut[0], cut[1], cut[2]);
    $display("NUL %h %h %h %h", nul[0], nul[1], nul[2], nul[3]);
    $display("bit [7:0] %h %h", vec[0], vec[1]);
    again = "hi";
    $display("assigned again %h %h %h %h %h",
             again[0], again[1], again[2], again[3], again[4]);
    r.b = "hi";
    $display("member %h %h %h %h %h", r.b[0], r.b[1], r.b[2], r.b[3], r.b[4]);
    show("hi");
  end
endmodule
