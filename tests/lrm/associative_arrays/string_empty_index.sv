// 7.8.2: "" is a valid index; delete("") removes that entry and no other.
module top;
  int a[string];
  initial begin
    a[""] = 1;
    a["x"] = 2;
    $display("exists %0d value %0d num %0d", a.exists(""), a[""], a.num());
    a.delete("");
    $display("exists %0d num %0d", a.exists(""), a.num());
  end
endmodule
