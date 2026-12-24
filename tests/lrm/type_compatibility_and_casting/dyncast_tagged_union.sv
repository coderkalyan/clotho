// $cast of a vector to a packed tagged union fails, and leaves the union as it was, when the
// tag names no member or has x or z bits. Unknown bits of the member do not matter. Three
// members take three of the four tags. Which ones is not assumed: the four exclusive-or to
// zero, so the exclusive or of the three used is the fourth.
module top;
  typedef union tagged packed {
    void A;
    bit [7:0] B;
    bit [7:0] C;
  } u_t;
  u_t u;
  logic [9:0] w;
  logic [1:0] tag_a, tag_b, tag_c, unused;
  int ok_a, ok_b, ok_c, ok;
  function automatic logic [1:0] tag_of(u_t v);
    logic [9:0] bits;
    bits = v;
    return bits[9:8];
  endfunction
  function automatic void show(string label, int result);
    if (u matches tagged B .x) $display("%s %0d, still B %h", label, result, x);
    else $display("%s %0d, no longer B", label, result);
  endfunction
  initial begin
    tag_a = tag_of(tagged A);
    tag_b = tag_of(tagged B 8'h00);
    tag_c = tag_of(tagged C 8'h00);
    unused = tag_a ^ tag_b ^ tag_c;
    ok_a = $cast(u, {tag_a, 8'h05});
    ok_b = $cast(u, {tag_b, 8'h05});
    ok_c = $cast(u, {tag_c, 8'h05});
    $display("members %0d %0d %0d", ok_a, ok_b, ok_c);
    u = tagged B 8'h77;
    ok = $cast(u, {unused, 8'h05});
    show("unused tag", ok);
    u = tagged B 8'h77;
    ok = $cast(u, 10'bx1_0000_0101);
    show("x in tag", ok);
    u = tagged B 8'h77;
    ok = $cast(u, 10'b0z_0000_0101);
    show("z in tag", ok);
    w = {tag_b, 8'b0110_xxxx};
    ok = $cast(u, w);
    show("x in member", ok);
  end
endmodule
