// 23.6: a period inside an escaped identifier does not separate two names.
module leaf #(parameter int ID = 0);
  int id = ID;
endmodule

module pair;
  leaf #(1) v();
endmodule

module top;
  pair u();
  leaf #(2) \u.v ();

  initial begin
    #1;
    $display("two names %0d", u.v.id);
    $display("one name %0d", \u.v .id);
    $display("from the top %0d", top.\u.v .id);
  end
endmodule
