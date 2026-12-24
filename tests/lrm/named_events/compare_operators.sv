// 15.5.5.3: ==, !=, === and !== compare an event with another event or null.
module t;
   event a, b;
   event a2 = a;
   event n = null, m = null;
   initial begin
      $display("same: %b %b %b %b", a == a2, a != a2, a === a2, a !== a2);
      $display("other: %b %b %b %b", a == b, a != b, a === b, a !== b);
      $display("event, null: %b %b %b %b", a == null, a != null, a === null, a !== null);
      $display("null, null: %b %b %b %b", n == null, n != null, n === null, n !== null);
      $display("both null: %b %b %b %b", n == m, n != m, n === m, n !== m);
   end
endmodule
