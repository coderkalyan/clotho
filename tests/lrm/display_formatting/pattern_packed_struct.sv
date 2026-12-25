// %p prints a packed structure as a pattern with named elements too, and
// applies the rules to each element: a nested packed structure is a pattern
// and an enumeration is a name. White space is removed before printing.
module top;
  typedef enum logic [1:0] {NOP, ADD, SUB} op_t;
  typedef struct packed {
    logic [3:0] x;
    logic [3:0] y;
  } pair_t;
  typedef struct packed {
    op_t   op;
    pair_t p;
  } ins_t;
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  ins_t v;
  initial begin
    v.op = ADD;
    v.p.x = 4'd1;
    v.p.y = 4'd2;
    $display("%s", squeeze($sformatf("%p", v)));
  end
endmodule
