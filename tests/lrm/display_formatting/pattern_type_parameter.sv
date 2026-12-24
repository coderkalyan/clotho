// %p of a property whose type is a class parameter follows the type of each
// specialization. White space is removed before printing.
module top;
  class Node;
    int k;
  endclass
  class Res #(type T = int);
    T val;
    virtual function string show();
      return $sformatf("%p", val);
    endfunction
  endclass
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  Res #(int)    ri;
  Res #(string) rs;
  Res #(Node)   rn;
  initial begin
    ri = new;
    rs = new;
    rn = new;
    ri.val = 42;
    rs.val = "hi";
    $display("int %s", squeeze(ri.show()));
    $display("string %s", squeeze(rs.show()));
    $display("class %s", squeeze(rn.show()));
  end
endmodule
