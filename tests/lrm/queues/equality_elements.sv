// 11.2.2, 11.4.5: equality of queues with struct elements, with elements wider than
// 64 bits, and === with string elements.
module top;
  typedef struct {
    logic [3:0] v;
    string s;
  } item_t;

  item_t a[$] = '{ '{4'd1, "a"}, '{4'd2, "b"} };
  item_t b[$] = '{ '{4'd1, "a"}, '{4'd2, "b"} };
  item_t c[$] = '{ '{4'bxxxx, "a"}, '{4'd2, "b"} };
  item_t d[$] = '{ '{4'bxxxx, "a"}, '{4'd2, "z"} };
  bit [95:0] e[$] = {96'h1_0000_0000_0000_0000_0005};
  bit [95:0] f[$] = {96'h1_0000_0000_0000_0000_0005};
  bit [95:0] g[$] = {96'h2_0000_0000_0000_0000_0005};
  string p[$] = {"one", "two"};
  string q[$] = {"one", "two"};
  string r[$] = {"one", "six"};

  initial begin
    $display("struct same %b %b", a == b, a != b);
    $display("struct open %b %b", a == c, a != c);
    $display("struct differs %b %b", a == d, a != d);
    $display("96 bits %b %b", e == f, e == g);
    $display("case strings same %b %b", p === q, p !== q);
    $display("case strings differ %b %b", p === r, p !== r);
  end
endmodule
